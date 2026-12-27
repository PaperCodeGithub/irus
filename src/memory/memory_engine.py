import uuid
import os

from memory.context_handler import ContextHandler
from memory.hot_memory import HotMemory
from memory.persistence_worker import PersistenceWorker
from memory.utils.semantic_memory import SemanticMemory
from memory.utils.procedural_memory import ProceduralMemory


class MemoryEngine:
    def __init__(self, root_dir="data"):
        self.root_dir = root_dir
        self.session_id = str(uuid.uuid4())

        self.hot_memory = None
        self.persistence = None
        self.context_handler = None
        self.database_path = None
        self.semantic_database_path = None
        self.table_name = None

        self.semantic_memory = None
        self.procedural_memory = None

        os.makedirs(self.root_dir, exist_ok=True)

    def initialize_conv(self, database_name, table_name):
        self.hot_memory = HotMemory(self.session_id)
        self.database_path = f"{self.root_dir}/episodic/{database_name}"
        self.semantic_database_path = f"{self.root_dir}/semantic"
        self.table_name = table_name

        self.semantic_memory = SemanticMemory(self.semantic_database_path)
        self.semantic_memory.initialize()

        self.procedural_memory = ProceduralMemory(
            f"{self.root_dir}/procedural_memory"
        )
        self.procedural_memory.load()

        self.persistence = PersistenceWorker(
            self.hot_memory,
            self.database_path,
            self.semantic_memory,
            self.table_name
        )

        self.context_handler = ContextHandler(
            self.hot_memory,
            self.database_path,
            self.semantic_memory,
            self.table_name,
            self.session_id
        )

        self.persistence.start()

    def save_conv(self, role, content):
        if self.hot_memory is None:
            raise RuntimeError("Conversation is not initialized")

        self.hot_memory.add_message(role, content)

    def get_context(self):
        if self.context_handler is None:
            raise RuntimeError("Conversation is not initialized")

        context = self.context_handler.get_context()

        context["procedural_memory"] = (
            self.procedural_memory.get_model_context()
        )

        return context

    def close(self):
        if self.persistence is not None:
            self.persistence.stop()
            self.persistence = None

        if self.context_handler is not None:
            self.context_handler.close()
            self.context_handler = None

        self.hot_memory = None