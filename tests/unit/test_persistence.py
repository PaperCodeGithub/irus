import sys
import sqlite3
import tempfile
import unittest

from pathlib import Path

PROJECT_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(PROJECT_ROOT / "src"))

from memory.memory_engine import MemoryEngine
from memory.persistence_worker import PersistenceWorker


class TestPersistenceWorker(unittest.TestCase):

    def setUp(self):
        self.temp_dir = tempfile.TemporaryDirectory()
        self.database_path = str(
            Path(self.temp_dir.name) / "test_conv.db"
        )

        # Initialize the database schema.
        self.memory = MemoryEngine(self.database_path)
        self.memory.initialize()
        self.memory.close()

        # Start the background persistence worker.
        self.worker = PersistenceWorker(self.database_path)
        self.worker.start()

    def tearDown(self):
        self.worker.stop()
        self.temp_dir.cleanup()

    def test_message_persistence(self):

        session_id = "test-session"

        self.worker.store_message(
            session_id, "user", "Hello IRUS"
        )

        self.worker.store_message(
            session_id, "assistant", "Hello!"
        )

        # Wait until all queued writes are processed.
        self.worker.write_queue.join()

        # Verify the database contents.
        db = sqlite3.connect(self.database_path)

        try:
            rows = db.execute(
                """
                SELECT session_id, role, content
                FROM conversations
                ORDER BY id ASC
                """
            ).fetchall()

        finally:
            db.close()

        self.assertEqual(len(rows), 2)

        self.assertEqual(
            rows[0],
            (session_id, "user", "Hello IRUS")
        )

        self.assertEqual(
            rows[1],
            (session_id, "assistant", "Hello!")
        )

    def test_shutdown_flushes_pending_messages(self):

        session_id = "shutdown-test"

        for i in range(100):
            self.worker.store_message(
                session_id,
                "user",
                f"Message {i}"
            )

        # Stop immediately, without manually joining the queue.
        self.worker.stop()

        db = sqlite3.connect(self.database_path)

        try:
            count = db.execute(
                """
                SELECT COUNT(*)
                FROM conversations
                WHERE session_id = ?
                """,
                (session_id,)
            ).fetchone()[0]

        finally:
            db.close()

        self.assertEqual(count, 100)

    def stop(self):
        if self.worker_thread is None:
            return

        if not self.worker_thread.is_alive():
            return

        self.write_queue.put(None)

        self.write_queue.join()
        self.worker_thread.join()

    def test_worker_survives_failed_write(self):

        # Invalid role/content values aren't rejected by the current schema,
        # so deliberately enqueue a malformed task instead.
        self.worker.write_queue.put(("invalid-task",))

        self.worker.store_message(
            "recovery-test",
            "user",
            "Worker is still alive"
        )

        self.worker.write_queue.join()

        self.assertTrue(self.worker.worker_thread.is_alive())


if __name__ == "__main__":
    unittest.main()
