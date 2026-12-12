#!/usr/bin/env python3
"""tests/check_openapi_responses.py on a small spec and log made here, and on docs/openapi.yaml."""

from __future__ import annotations

import importlib.util
import json
import pathlib
import tempfile
import unittest

try:
    import jsonschema  # noqa: F401
    import yaml
except ImportError:  # CI installs both (ci.yml); a local run without them skips this test
    yaml = None

REPO_DIR = pathlib.Path(__file__).resolve().parent.parent

SPEC = {
    "openapi": "3.1.0",
    "paths": {
        "/api/items": {"get": {"responses": {
            "200": {"description": "ok", "content": {"application/json": {"schema": {
                "type": "object", "required": ["items"],
                "properties": {"items": {"type": "array", "items": {"$ref": "#/components/schemas/Item"}}}}}}},
            "503": {"$ref": "#/components/responses/Busy"}}}},
        "/api/items/{id}": {"get": {"responses": {"200": {"description": "ok"}, "4XX": {"description": "bad"}}}},
        "/api/items/new": {"post": {"responses": {"201": {"description": "made"}}}},
        "/api/name": {"get": {"responses": {"200": {"description": "ok", "content": {
            "text/plain": {"schema": {"type": "string"}}}}}}},
        "/old/items": {"$ref": "#/paths/~1api~1items"},
    },
    "components": {
        "schemas": {"Item": {"type": "object", "required": ["id"], "properties": {"id": {"type": "integer"}}}},
        "responses": {"Busy": {"description": "busy"}},
    },
}


@unittest.skipIf(yaml is None, "PyYAML or jsonschema is not installed")
class CheckResponses(unittest.TestCase):
    def setUp(self):
        spec = importlib.util.spec_from_file_location("check", REPO_DIR / "tests" / "check_openapi_responses.py")
        assert spec and spec.loader
        self.mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(self.mod)

    def check(self, *exchanges: dict) -> list[str]:
        with tempfile.NamedTemporaryFile("w", suffix=".jsonl") as f:
            for x in exchanges:
                f.write(json.dumps({"content_type": "application/json", "body": None, **x}) + "\n")
            f.flush()
            return self.mod.check(pathlib.Path(f.name), self.mod.Spec(SPEC))

    def test_a_response_as_documented(self):
        self.assertEqual(self.check(
            {"method": "GET", "path": "/api/items?x=1", "status": 200, "body": {"items": [{"id": 1}]}},
            {"method": "GET", "path": "/api/items", "status": 503, "content_type": "", "body": ""},
            {"method": "GET", "path": "/api/items/7", "status": 404},  # 4XX
            {"method": "POST", "path": "/api/items/new", "status": 201},  # literal before {id}
            {"method": "GET", "path": "/old/items", "status": 503},  # an old path ($ref)
            {"method": "GET", "path": "/nowhere", "status": 404},  # refused: fine
            {"method": "DELETE", "path": "/api/items", "status": 405},
            {"method": "GET", "path": "/api/test/x", "status": 200},  # test build only
            {"method": "GET", "path": "/api/items", "status": 0},  # no answer
            # a media type with parameters, in another case
            {"method": "GET", "path": "/api/items", "status": 200, "content_type": "Application/JSON; charset=utf-8",
             "body": {"items": []}},
            # text that looks like JSON is still text
            {"method": "GET", "path": "/api/name", "status": 200, "content_type": "text/plain", "body": "123"},
        ), [])

    def test_each_kind_of_difference(self):
        problems = self.check(
            {"method": "GET", "path": "/nowhere", "status": 200},
            {"method": "DELETE", "path": "/api/items", "status": 200},
            {"method": "POST", "path": "/api/items/new", "status": 500},
            {"method": "GET", "path": "/api/items", "status": 200, "body": {"items": [{"id": "1"}]}},
            {"method": "GET", "path": "/old/items", "status": 200, "body": {}},
            {"method": "GET", "path": "/api/name", "status": 200, "body": "x"},  # JSON, not text/plain
            {"method": "GET", "path": "/api/items", "status": 200, "content_type": "", "body": "x"},
        )
        text = "\n".join(problems)
        self.assertIn("GET /nowhere: path not in the spec (status 200)", text)
        self.assertIn("DELETE /api/items: method not in the spec", text)
        self.assertIn("POST /api/items/new: status 500 not in the spec", text)
        self.assertIn("items/0/id: '1' is not of type 'integer'", text)
        self.assertIn("(body): 'items' is a required property", text)
        self.assertIn("GET /api/name 200: content type application/json not in the spec", text)
        self.assertIn("GET /api/items 200: content type (none) not in the spec", text)
        self.assertEqual(len(problems), 7)

    def test_an_old_path_has_the_methods_of_the_daemon(self):
        # A path item $ref copies every method of its target. The daemon answers only POST on
        # /api/activity-start (http_api_activities.c), so it cannot be a $ref to /api/activity (GET, POST).
        spec = yaml.safe_load((REPO_DIR / "docs" / "openapi.yaml").read_text())
        self.assertNotIn("/api/activity-start", spec["paths"])

    def test_the_hub_spec_loads_and_its_references_resolve(self):
        spec = self.mod.Spec(yaml.safe_load((REPO_DIR / "docs" / "openapi.yaml").read_text()))
        for _, template, item in spec.paths:
            for method, op in item.items():
                if method not in self.mod.METHODS:
                    continue
                for code in op.get("responses", {}):
                    if code.isdigit():
                        self.assertIsNotNone(spec.response(op, int(code)), f"{method} {template} {code}")


    def test_each_hub_operation_lists_server_busy(self):
        # ServerBusy says that any request can get 503 (every worker busy). The tests do not
        # cause it, so the response check cannot find an operation that does not list it.
        spec = self.mod.Spec(yaml.safe_load((REPO_DIR / "docs" / "openapi.yaml").read_text()))
        missing = [f"{method.upper()} {template}" for _, template, item in spec.paths
                   for method, op in item.items()
                   if method in self.mod.METHODS and "503" not in op.get("responses", {})]
        self.assertEqual(missing, [])

if __name__ == "__main__":
    unittest.main()
