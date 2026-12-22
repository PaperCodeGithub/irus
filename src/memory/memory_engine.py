import sqlite3
import uuid
import os

class MemoryEngine:

    def __init__(self, database_path="data/conv.db"):
        self.database_path = database_path
        self.db = None

    def initialize(self):
        os.makedirs(os.path.dirname(self.database_path), exist_ok=True)

        self.db = sqlite3.connect(self.database_path)
        self.create_tables()

    def create_tables(self):
        self.db.executescript("""
            CREATE TABLE IF NOT EXISTS conversations (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                session_id TEXT NOT NULL,
                role TEXT NOT NULL,
                content TEXT NOT NULL,
                timestamp DATETIME DEFAULT CURRENT_TIMESTAMP
            );
        """)

        self.db.commit()

    def store_message(self, session_id, role, content):
        self.db.execute(
            """
            INSERT INTO conversations (session_id, role, content)
            VALUES (?, ?, ?)
            """,
            (session_id, role, content)
        )

        self.db.commit()

    def get_history(self, session_id):
        cursor = self.db.execute(
            """
            SELECT role, content, timestamp
            FROM conversations
            WHERE session_id = ?
            ORDER BY id ASC
            """,
            (session_id,)
        )

        rows = cursor.fetchall()
        cursor.close()

        return [
            {
                "role": row[0],
                "content": row[1],
                "timestamp": row[2]
            }
            for row in rows
        ]


    def get_full_context(self, session_id, hot_memory):
        with hot_memory.condition:

            cursor = self.db.execute(
                """
                SELECT role, content
                FROM conversations
                WHERE session_id = ?
                ORDER BY id ASC
                """,
                (session_id,)
            )

            db_history = [
                {
                    "role": row[0],
                    "content": row[1]
                }
                for row in cursor.fetchall()
            ]

            hot_history = [
                {
                    "role": message["role"],
                    "content": message["content"]
                }
                for message in hot_memory.messages
            ]

            return db_history + hot_history

    def create_session(self):
        return str(uuid.uuid4())

    def close(self):
        if self.db is not None:
            self.db.close()
            self.db = None