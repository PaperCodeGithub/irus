import uuid
from pathlib import Path

from memory.context_handler import ContextHandler
from memory.hot_memory import HotMemory
from memory.persistence_worker import PersistenceWorker
from memory.utils.semantic_memory import SemanticMemory
from memory.utils.procedural_memory import ProceduralMemory


class MemoryEngine:
    def __init__(self, root_dir="data"):
        self.root_dir = Path(root_dir)
        self.root_dir.mkdir(parents=True, exist_ok=True)
        self.session_id = str(uuid.uuid4())
        self._reset()

    def _reset(self):
        self.hot_memory = None
        self.persistence = None
        self.context_handler = None
        self.semantic_memory = None
        self.procedural_memory = None
        self.database_path = None
        self.semantic_database_path = None
        self.table_name = None

    def initialize_conv(self, database_name, table_name):
        if not table_name.isidentifier():
            raise ValueError(f"Invalid table name: {table_name!r}")

        self.close()

        try:
            episodic_dir = self.root_dir / "episodic"
            episodic_dir.mkdir(parents=True, exist_ok=True)

            self.database_path = str(episodic_dir / database_name)
            self.semantic_database_path = str(self.root_dir / "semantic")
            self.table_name = table_name
            self.hot_memory = HotMemory(self.session_id)

            self.procedural_memory = ProceduralMemory(
                str(self.root_dir / "procedural_memory")
            )
            self.procedural_memory.load()

            self.semantic_memory = SemanticMemory(self.semantic_database_path)
            self.semantic_memory.initialize()
            
            self.semantic_memory.search_memory("warmup", n_results=1)

            self.context_handler = ContextHandler(
                self.hot_memory, self.database_path, self.semantic_memory,
                self.table_name, self.session_id
            )

            worker = PersistenceWorker(
                self.hot_memory, self.database_path,
                self.semantic_memory, self.table_name
            )
            worker.start()
            self.persistence = worker
        except Exception:
            self.close()
            raise

    def _check_initialized(self):
        if self.persistence is None:
            raise RuntimeError("Conversation is not initialized")

    def save_conv(self, role, content):
        self._check_initialized()

        if content and content.strip():
            self.hot_memory.add_message(role, content)

    def get_context(self, text):
        self._check_initialized()

        context = self.context_handler.get_context(text)
        context["procedural_memory"] = (
            self.procedural_memory.get_model_context()
        )
        return context

    def close(self):
        try:
            if self.persistence is not None:
                self.persistence.stop()  # worker first: it uses the stores
        finally:
            try:
                if self.semantic_memory is not None:
                    self.semantic_memory.close()
            finally:
                self._reset()