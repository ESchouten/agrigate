"""Holds what an Agrigate answers against its description (openapi.yaml): nothing missing, nothing that is
not described. The tests hold every answer they get against it; by hand, a running one:

    python3 api/check.py http://localhost:8080 [token]
"""
import json, re, sys, urllib.parse, urllib.request
from pathlib import Path

import yaml   # pip install pyyaml jsonschema
from jsonschema import Draft202012Validator, FormatChecker

API = yaml.safe_load((Path(__file__).parent / "openapi.yaml").read_text(encoding="utf-8"))
FORMATS = FormatChecker(formats=())
FORMATS.checks("date-time")(lambda v: v is None or bool(re.fullmatch(r"\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d\.\d{3}Z", v)))
FORMATS.checks("date")(lambda v: v is None or bool(re.fullmatch(r"\d{4}-\d\d-\d\d", v)))


def closed(node, whole=True):
    """A schema that takes no field it does not describe. A part of an allOf is not whole: the whole is."""
    if isinstance(node, list):
        return [closed(n) for n in node]
    if not isinstance(node, dict):
        return node
    out = {k: [closed(n, False) for n in v] if k == "allOf" else {n: closed(s) for n, s in v.items()} if k == "properties" else closed(v) if k in ("items", "oneOf") else v
           for k, v in node.items()}
    return {**out, "unevaluatedProperties": False} if whole else out


PARTS = {"schemas": {name: closed(s, False) for name, s in API["components"]["schemas"].items()}}


def check(method: str, path: str, status: int, answer: dict) -> None:
    """AssertionError when `answer` is not what the description gives for that call."""
    path = path.partition("?")[0].rstrip("/")
    for described, methods in API["paths"].items():
        if re.fullmatch(re.sub(r"\{\w+\}", "[^/]+", described), path) and method.lower() in methods:
            response = methods[method.lower()]["responses"].get(str(status))
            break
    else:
        response = {"$ref": "#/components/responses/Refused"} if status >= 400 else None
    assert response or status in (400, 401, 503), f"{method} {path} is not described with status {status}"
    if not response or "$ref" in response:
        response = API["components"]["responses"][response["$ref"].rpartition("/")[2] if response else "Refused"]
    schema = {**closed(response["content"]["application/json"]["schema"]), "components": PARTS}
    wrong = sorted(Draft202012Validator(schema, format_checker=FORMATS).iter_errors(answer), key=lambda e: -len(e.path))
    assert not wrong, f"{method} {path}: {'/'.join(map(str, wrong[0].path))}: {wrong[0].message[:500]}"


def main(url: str, token: str = "") -> None:
    def get(path: str) -> dict:
        request = urllib.request.Request(url.rstrip("/") + path, headers={"Authorization": "Bearer " + token} if token else {})
        with urllib.request.urlopen(request, timeout=30) as answer:
            status, said = answer.status, json.loads(answer.read())
        check("GET", path, status, said)
        print("ok", path)
        return said
    for path in ("/api", "/api/drivers", "/api/events"):
        get(path)
    for path, key in (("/api/machines", "id"), ("/api/animals", "number"), ("/api/sources", "id")):
        for one in get(path)[path[5:]][:3]:
            get(f"{path}/{urllib.parse.quote(str(one[key]), safe='')}")


if __name__ == "__main__":
    main(*sys.argv[1:])
