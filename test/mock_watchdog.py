# mock_watchdog.py — 本地模拟 necessi watchdog，用于测试产量/效率查询
from http.server import BaseHTTPRequestHandler, HTTPServer
import json

COUNT = {
    "success": True,
    "message": "ok",
    "data": {
        "release_count": 120,
        "failed_count": 2,
        "ng_back_count": 1,
        "oversize_back_count": 0,
        "rolling_back_count": 0,
        "hourly_counts": [
            {
                "hour": "2026-05-19_14",
                "release_count": 60,
                "failed_count": 1,
                "ng_back_count": 0,
                "oversize_back_count": 0,
                "rolling_back_count": 0,
            },
            {
                "hour": "2026-05-19_15",
                "release_count": 60,
                "failed_count": 1,
                "ng_back_count": 1,
                "oversize_back_count": 0,
                "rolling_back_count": 0,
            },
        ],
    },
}

EFF = {
    "success": True,
    "message": "ok",
    "data": {
        "items": [
            {
                "start_time": "2026-05-19_14:00",
                "end_time": "2026-05-19_14:05",
                "release_count": 30,
                "efficiency": 360.0,
            }
        ]
    },
}


class Handler(BaseHTTPRequestHandler):
    def do_POST(self):
        body = COUNT if "counts" in self.path else EFF
        data = json.dumps(body).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, format, *args):
        print(f"[mock-watchdog] {args[0]}")


if __name__ == "__main__":
    print("Mock watchdog listening on http://0.0.0.0:18082")
    HTTPServer(("0.0.0.0", 18082), Handler).serve_forever()
