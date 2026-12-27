
import threading
import sqlite3
import time

from memory.utils.episodic_memory import EpisodicMemory
from memory.agent.memory_agent import MemoryAgent

class PersistenceWorker:

    def __init__(self, hot_memory, database_path, semantic_memory, table_name):
        self.hot_memory = hot_memory
        self.database_path = database_path
        self.table_name = table_name
        self.semantic_memory = semantic_memory

        self.worker_thread = None
        self.running = False

        self.memory_agent = MemoryAgent(
            model="qwen3.5:4b", 
            semantic_memory=self.semantic_memory, 
            think=False
        )


    def _worker(self):
        conv = EpisodicMemory(self.database_path)
        conv.initialize()

        self.memory_agent.initialize()

        if not conv.table_exists(self.table_name):
            conv.create_table(self.table_name)

        try:
            while True:
                with self.hot_memory.condition:

                    while not self.hot_memory.messages and self.running:
                        self.hot_memory.condition.wait()

                    if not self.hot_memory.messages and not self.running:
                        break

                    message = self.hot_memory.messages[0]

                    try:
                        message_id = conv.store_message(
                            self.table_name,
                            message["session_id"],
                            message["role"],
                            message["content"]
                        )

                        self.hot_memory.messages.popleft()

                    except sqlite3.Error as error:
                        print(
                            f"[IRUS] Persistence error: {error}",
                            flush=True
                        )
                        message = None

                if message is not None:
                    self._process_message({
                        "message_id": message_id,
                        "session_id": message["session_id"],
                        "role": message["role"],
                        "content": message["content"]
                    })

                with self.hot_memory.condition:
                    if self.hot_memory.messages:
                        continue

                time.sleep(0.1)

        finally:
            conv.close()
            self.memory_agent.close()

    def _process_message(self, message):
        try:
            self.memory_agent.process(message)

        except Exception as error:
            print(
                f"[IRUS] Semantic memory processing error: {error}",
                flush=True
            )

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
        self.worker_thread = None
