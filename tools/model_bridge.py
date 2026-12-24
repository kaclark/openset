#!/usr/bin/env python3
"""Bounded adapter for an OpenAI-compatible or Ollama chat endpoint.

The model proposes OpenSet source. The browser must review and run it through
the C/WASM evaluator; this adapter never executes model output.
"""

import hmac
import json
import os
from pathlib import Path
import sys
from urllib.error import HTTPError, URLError
from urllib.parse import urlparse
from urllib.request import Request, urlopen

SYSTEM = """You are an OpenSet agent. Return only executable OpenSet Typst-subset source, no markdown.
Your next turn must be a short self-contained contribution to the accumulated program.
Write one-line statements using only these forms:
#let name = $ expression $
#eval $ expression $
#assert $ predicate $
#theorem name = $ predicate $
#step name = $ equality $ by refl
Expressions use finite lists [1, 2], finite sets {1, 2}, comprehensions
{x * x | x in domain, predicate}, integers, strings, + - * / %, len,
range, in, and, or, not, forall, and exists. Use only ASCII operators.
Document the turn in executable source with these bindings:
#let say = $ "one brief sentence to the user" $
#let reason = $ "one brief public rationale, not private reasoning" $
Then use #eval $ say $ and #eval $ reason $. Add useful work and a
checkable claim when possible. Names from earlier turns remain available.
Do not use standard Typst functions, multiline equations, or Markdown fences.
"""


def emit(**data):
    print(json.dumps(data, ensure_ascii=False, separators=(",", ":")))


def complete(messages, token):
    url = os.getenv("OPENSET_MODEL_URL", "").strip()
    model = os.getenv("OPENSET_MODEL_NAME", "").strip()
    access = os.getenv("OPENSET_MODEL_ACCESS_TOKEN", "")
    if not url or not model or not access:
        raise ValueError("Model connector is not configured")
    parsed = urlparse(url)
    if parsed.scheme not in ("http", "https") or not parsed.netloc:
        raise ValueError("Model URL must be HTTP or HTTPS")
    if not isinstance(token, str) or not hmac.compare_digest(token.encode(), access.encode()):
        raise ValueError("Model access token is invalid")
    payload = {"model": model, "stream": False, "messages": messages}
    headers = {"Content-Type": "application/json", "Accept": "application/json"}
    api_key = os.getenv("OPENSET_MODEL_API_KEY", "")
    if api_key:
        headers["Authorization"] = f"Bearer {api_key}"
    message = Request(url, data=json.dumps(payload).encode(), headers=headers, method="POST")
    try:
        with urlopen(message, timeout=18) as response:
            raw = response.read(65537)
        if len(raw) > 65536:
            raise ValueError("Model response is too large")
        data = json.loads(raw)
        if isinstance(data.get("choices"), list) and data["choices"]:
            source = data["choices"][0].get("message", {}).get("content")
        else:
            source = data.get("message", {}).get("content")
        if not isinstance(source, str):
            raise ValueError("Model did not return text")
        if not source.strip() or len(source) > 8000 or "\x00" in source:
            raise ValueError("Model source is empty or too large")
        return model, source.strip()
    except HTTPError as error:
        raise ValueError(f"Model endpoint returned HTTP {error.code}") from None
    except (URLError, TimeoutError):
        raise ValueError("Model endpoint could not be reached") from None


def main():
    try:
        request = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
    except (IndexError, OSError, ValueError):
        emit(ok=False, error="Invalid model request")
        return
    if not isinstance(request, dict):
        emit(ok=False, error="Invalid model request")
        return
    task, context, feedback = request.get("task"), request.get("context", ""), request.get("feedback", "")
    if (not isinstance(task, str) or not task.strip() or len(task) > 1000
            or not isinstance(context, str) or len(context) > 10000
            or not isinstance(feedback, str) or len(feedback) > 8000):
        emit(ok=False, error="Task, context, or feedback is too long")
        return
    try:
        model, source = complete([
            {"role": "system", "content": SYSTEM},
            {"role": "user", "content": f"Task:\n{task.strip()}\n\nEarlier executable turns:\n{context}\n\nExecution evidence:\n{feedback}"},
        ], request.get("token"))
        source = source.strip()
        if source.startswith("```"):
            lines = source.splitlines()
            if len(lines) >= 3 and lines[-1].strip() == "```":
                source = "\n".join(lines[1:-1]).strip()
        if not source or len(source) > 8000 or "\x00" in source:
            raise ValueError("Model source is empty or too large")
        emit(ok=True, model=model, source=source)
    except (ValueError, UnicodeError) as error:
        emit(ok=False, error=str(error))


if __name__ == "__main__":
    main()
