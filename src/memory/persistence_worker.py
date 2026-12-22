import threading
import sqlite3
import time

class PersistenceWorker:

    def __init__(self, hot_memory, database_path="data/conv.db"):
        self.hot_memory = hot_memory
        self.database_path = database_path
        self.worker_thread = None
        self.running = False

    def _worker(self):
        db = sqlite3.connect(self.database_path)

        db.execute("""
            CREATE TABLE IF NOT EXISTS conversations (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                session_id TEXT NOT NULL,
                role TEXT NOT NULL,
                content TEXT NOT NULL,
                timestamp DATETIME DEFAULT CURRENT_TIMESTAMP
            )
        """)
        db.commit()

        while True:
            with self.hot_memory.condition:
                while not self.hot_memory.messages and self.running:
                    self.hot_memory.condition.wait()

                if not self.hot_memory.messages and not self.running:
                    break

                message = self.hot_memory.messages[0]

            try:
                with self.hot_memory.condition:

                    message = self.hot_memory.messages[0]

                    db.execute(
                        """
                        INSERT INTO conversations
                        (session_id, role, content)
                        VALUES (?, ?, ?)
                        """,
                        (
                            message["session_id"],
                            message["role"],
                            message["content"]
                        )
                    )

                    db.commit()
                    self.hot_memory.messages.popleft()

            except sqlite3.Error as error:
                db.rollback()
                print(f"[IRUS] Persistence error: {error}", flush=True)
                time.sleep(1)

        db.close()

    def start(self):
        self.running = True

        self.worker_thread = threading.Thread(
            target=self._worker,
            daemon=True
        )

        self.worker_thread.start()

    def stop(self):
        if self.worker_thread is None:
            return

        with self.hot_memory.condition:
            self.running = False
            self.hot_memory.condition.notify_all()

        self.worker_thread.join()