#!/usr/bin/env python3
"""Check the HTTP exchanges of a test run against docs/openapi.yaml.

tests/hub_harness.py appends each exchange to the file in HUB_HTTP_LOG (one JSON object per line:
method, path, status, content_type, body). This script reports each response that the spec does
not describe: a path or method that is not in it, a status code that the operation does not
list, and a JSON body that does not match the response schema (where the spec has one).

A request to a path or method that the spec does not have is fine if the daemon refused it
(404, 405): the tests send such requests on purpose. Paths under /api/test/ exist only in the
test build of hub_daemon (TEST_HARNESS) and are not checked.

Usage: tests/check_openapi_responses.py LOG [--spec docs/openapi.yaml]
Exit status 1 if a response is not in the spec. Needs PyYAML and jsonschema.
"""

from __future__ import annotations

import argparse
import collections
import json
import pathlib
import re
import sys

import jsonschema
import yaml

REPO_DIR = pathlib.Path(__file__).resolve().parent.parent
METHODS = ("get", "put", "post", "delete", "patch", "head", "options")
TEST_ONLY = "/api/test/"


def path_regex(template: str) -> re.Pattern[str]:
    parts = re.split(r"(\{[^}/]+\})", template)
    return re.compile("^" + "".join("[^/]+" if p.startswith("{") else re.escape(p) for p in parts) + "$")


class Spec:
    def __init__(self, spec: dict):
        self.spec = spec
        # a literal path wins over a template (/api/devices/new before /api/devices/{id})
        self.paths = sorted(
            ((path_regex(t), t, self.path_item(item)) for t, item in spec.get("paths", {}).items()),
            key=lambda x: x[1].count("{"),
        )
        self.validator = jsonschema.Draft202012Validator(spec)

    def path_item(self, item: dict) -> dict:
        """A path item, or the one its $ref names (an old path: '#/paths/~1api~1device-save')"""
        ref = item.get("$ref")
        if ref is None:
            return item
        if not ref.startswith("#/paths/"):
            raise ValueError(f"path item $ref {ref}: only #/paths/... is supported")
        name = ref[len("#/paths/"):].replace("~1", "/").replace("~0", "~")
        return self.path_item(self.spec["paths"][name])

    def response(self, op: dict, status: int) -> dict | None:
        responses = op.get("responses", {})
        for key in (str(status), f"{str(status)[0]}XX", f"{str(status)[0]}xx", "default"):
            if key in responses:
                r = responses[key]
                return self.ref(r["$ref"]) if "$ref" in r else r
        return None

    def ref(self, ref: str) -> dict:
        node = self.spec
        for part in ref.removeprefix("#/").split("/"):
            node = node[part.replace("~1", "/").replace("~0", "~")]
        return node

    def operation(self, path: str, method: str) -> tuple[str | None, dict | None]:
        for rx, template, ops in self.paths:
            if rx.match(path):
                return template, ops.get(method.lower())
        return None, None

    def schema_errors(self, resp: dict, content_type: str, body) -> list[str]:
        content = {k.lower(): v for k, v in (resp.get("content") or {}).items()}
        if not content:  # the spec gives no body for this response
            return []
        mtype = content_type.split(";")[0].strip().lower()
        media = content.get(mtype)
        if media is None:
            return [f"content type {mtype or '(none)'} not in the spec"]
        if "schema" not in media:
            return []
        # $ref in the schema resolves against the whole spec (#/components/...)
        v = self.validator.evolve(schema=media["schema"])
        return [f"{'/'.join(map(str, e.absolute_path)) or '(body)'}: {e.message}" for e in v.iter_errors(body)]


def check(log: pathlib.Path, spec: Spec) -> list[str]:
    problems: dict[str, int] = collections.Counter()
    seen = 0
    for line in log.read_text().splitlines():
        if not line.strip():
            continue
        x = json.loads(line)
        status = x["status"]
        if status == 0:  # no answer (the test stopped the daemon, a time-out)
            continue
        seen += 1
        path = x["path"].split("?", 1)[0]
        method = x["method"]
        if path.startswith(TEST_ONLY):
            continue
        template, op = spec.operation(path, method)
        if template is None:
            if status not in (404, 405):
                problems[f"{method} {path}: path not in the spec (status {status})"] += 1
            continue
        if op is None:
            if status not in (404, 405):
                problems[f"{method} {template}: method not in the spec (status {status})"] += 1
            continue
        resp = spec.response(op, status)
        if resp is None:
            problems[f"{method} {template}: status {status} not in the spec"] += 1
            continue
        for e in spec.schema_errors(resp, x.get("content_type", ""), x.get("body")):
            problems[f"{method} {template} {status}: {e}"] += 1
    print(f"{seen} responses checked against the spec, {len(problems)} kinds of difference")
    return [f"{p} ({n}x)" for p, n in sorted(problems.items())]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("log", type=pathlib.Path)
    ap.add_argument("--spec", type=pathlib.Path, default=REPO_DIR / "docs" / "openapi.yaml")
    a = ap.parse_args()
    problems = check(a.log, Spec(yaml.safe_load(a.spec.read_text())))
    for p in problems:
        print(p)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
