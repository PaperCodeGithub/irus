import uuid
import os

from memory.utils.conv_manager import ConvManager
from memory.hot_memory import HotMemory
from memory.persistence_worker import PersistenceWorker

class MemoryEngine:

    def __init__(self, root_dir="data"):
        self.root_dir = root_dir        
        self.session_id = str(uuid.uuid4())

        self.hot_memory = None
        self.persistence = None
        self.database_path = None
        self.table_name = None      

        os.makedirs(self.root_dir, exist_ok=True)

    def initialize_conv(self, database_name, table_name):
        self.hot_memory = HotMemory(self.session_id)
        self.database_path = f"{self.root_dir}/{database_name}"
        self.table_name = table_name
        self.persistence = PersistenceWorker(self.hot_memory, f"{self.root_dir}/{database_name}", table_name)
        self.persistence.start()
        
    def save_conv(self, role, content):
        self.hot_memory.add_message(role, content)

    def get_context(self):
        if self.hot_memory is None:
            raise RuntimeError("Conversation is not initialized")

        conv = ConvManager(self.database_path)
        conv.initialize()

        try:
            with self.hot_memory.condition:

                if not conv.table_exists(self.table_name):
                    db_history = []
                else:
                    db_history = conv.get_history(
                        self.table_name,
                        self.session_id
                    )

                hot_history = [
                    {
                        "role": message["role"],
                        "content": message["content"]
                    }
                    for message in self.hot_memory.messages
                    if message["session_id"] == self.session_id
                ]

                return [
                    {
                        "role": message["role"],
                        "content": message["content"]
                    }
                    for message in db_history
                ] + hot_history

        finally:
            conv.close()

    def close(self):

        if self.persistence is not None:
            self.persistence.stop()
            self.persistence = None

        self.hot_memory = None