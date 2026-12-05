import json
import os
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

MODELS = [m for m in os.environ.get(
    "FAKE_MODELS", "deepseek-r1:1.5b,deepseek-r1:7b").split(",") if m]


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        pass

    def _json(self, obj):
        data = json.dumps(obj, ensure_ascii=False).encode("utf-8")
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        if self.path.startswith("/api/version"):
            self._json({"version": "0.0.0-fake"})
        elif self.path.startswith("/api/tags"):
            self._json({"models": [{"name": n, "model": n} for n in MODELS]})
        else:
            self._json({})

    def do_POST(self):
        length = int(self.headers.get("Content-Length") or 0)
        if length:
            self.rfile.read(length)
        if not self.path.startswith("/api/chat"):
            self._json({"error": "not supported"})
            return

        self.send_response(200)
        self.send_header("Content-Type", "application/x-ndjson")
        self.send_header("Transfer-Encoding", "chunked")
        self.end_headers()

        def chunk(obj):
            body = (json.dumps(obj, ensure_ascii=False) + "\n").encode("utf-8")
            self.wfile.write(b"%X\r\n" % len(body) + body + b"\r\n")
            self.wfile.flush()

        try:
            chunk({"message": {"role": "assistant", "thinking": "先想一下：用户打了个招呼。"}, "done": False})
            time.sleep(0.2)
            pieces = [
                "# 数学公式测试\n\n",
                "质能方程 $E=mc^2$，希腊字母 $\\alpha + \\beta = \\gamma$。\n\n",
                "求和 $\\sum_{i=1}^{n} i = \\frac{n(n+1)}{2}$，积分 $\\int_0^\\infty e^{-x} dx = 1$。\n\n",
                "$$\\frac{a}{b} = \\sqrt{x^2 + y^2}$$\n\n",
                "集合：$x \\in \\mathbb{R}$，$A \\subseteq B$，$\\forall x > 0$。\n",
            ]
            for piece in pieces:
                chunk({"message": {"role": "assistant", "content": piece}, "done": False})
                time.sleep(0.15)
            chunk({"message": {"role": "assistant", "content": ""}, "done": True, "done_reason": "stop",
                   "eval_count": 64, "eval_duration": 1600000000,
                   "prompt_eval_count": 20, "prompt_eval_duration": 200000000})
            self.wfile.write(b"0\r\n\r\n")
            self.wfile.flush()
        except Exception:
            pass
        self.close_connection = True


def main():
    server = ThreadingHTTPServer(("127.0.0.1", 11434), Handler)
    server.serve_forever()


if __name__ == "__main__":
    main()
