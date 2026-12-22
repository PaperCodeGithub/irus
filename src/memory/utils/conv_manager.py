import sqlite3
import os
from pathlib import Path

class ConvManager:
    
    def __init__(self, database_path):
        self.database_path = Path(database_path)
        self.db = None

    def initialize(self):
        self.database_path.parent.mkdir(parents=True, exist_ok=True)

        self.db = sqlite3.connect(
            self.database_path,
            timeout=30
        )
    
    def create_table(self, table_name):

        if self.db is None:
            raise RuntimeError("Database is not initialized")

        if not table_name.isidentifier():
            raise ValueError("Invalid table name")

        self.db.execute(f"""
            CREATE TABLE IF NOT EXISTS {table_name} (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                session_id TEXT NOT NULL,
                role TEXT NOT NULL,
                content TEXT NOT NULL,
                timestamp DATETIME DEFAULT CURRENT_TIMESTAMP
            )
        """)

        self.db.commit()
    
    def store_message(self, table_name, session_id, role, content):

        if self.db is None:
            raise RuntimeError("Database is not initialized")

        if not table_name.isidentifier():
            raise ValueError("Invalid table name")

        self.db.execute(
            f"""
            INSERT INTO {table_name}
            (session_id, role, content)
            VALUES (?, ?, ?)
            """,
            (session_id, role, content)
        )

        self.db.commit()

    def get_history(self, table_name, session_id):

        if self.db is None:
            raise RuntimeError("Database is not initialized")

        if not table_name.isidentifier():
            raise ValueError("Invalid table name")

        cursor = self.db.execute(
            f"""
            SELECT role, content, timestamp
            FROM {table_name}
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

    def table_exists(self, table_name):
        if self.db is None:
            raise RuntimeError("Database is not initialized")

        if not table_name.isidentifier():
            raise ValueError("Invalid table name")

        cursor = self.db.execute(
            """
            SELECT 1
            FROM sqlite_master
            WHERE type = 'table'
            AND name = ?
            """,
            (table_name,)
        )

        exists = cursor.fetchone() is not None
        cursor.close()

        return exists


    def close(self):
        if self.db is not None:
            self.db.close()
            self.db = None