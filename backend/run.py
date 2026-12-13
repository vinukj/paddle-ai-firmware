import os
from app.server import serve

if __name__ == "__main__":
    serve(
        host=os.environ.get("PADDLE_BACKEND_HOST", "127.0.0.1"),
        port=int(os.environ.get("PADDLE_BACKEND_PORT", "8000")),
        db_path=os.environ.get("PADDLE_BACKEND_DB"),
    )
