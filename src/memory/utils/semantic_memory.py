
import chromadb
from pathlib import Path


class SemanticMemory:
    def __init__(self, database_path, collection_name="irus_semantic_memory"):
        self.database_path = Path(database_path)
        self.collection_name = collection_name

        self.client = None
        self.collection = None

    def initialize(self):
        self.database_path.mkdir(parents=True, exist_ok=True)

        self.client = chromadb.PersistentClient(
            path=str(self.database_path)
        )

        self.collection = self.client.get_or_create_collection(
            name=self.collection_name,
            metadata={"hnsw:space": "cosine"}
        )

    def _check_initialized(self):
        if self.collection is None:
            raise RuntimeError("Semantic memory is not initialized")

    def add_memory(self, memory_id, document, metadata):
        self._check_initialized()

        self.collection.add(
            ids=[str(memory_id)],
            documents=[document],
            metadatas=[metadata]
        )

    def update_memory(self, memory_id, document=None, metadata=None):
        self._check_initialized()

        data = {"ids": [str(memory_id)]}

        if document is not None:
            data["documents"] = [document]

        if metadata is not None:
            data["metadatas"] = [metadata]

        self.collection.update(**data)

    def upsert_memory(self, memory_id, document, metadata):
        self._check_initialized()

        self.collection.upsert(
            ids=[str(memory_id)],
            documents=[document],
            metadatas=[metadata]
        )

    def delete_memory(self, memory_id):
        self._check_initialized()

        self.collection.delete(
            ids=[str(memory_id)]
        )

    def search_memory(self, query, n_results=5, where=None):
        self._check_initialized()

        count = self.collection.count()

        if count == 0:
            return {
                "ids": [],
                "documents": [],
                "metadatas": [],
                "distances": []
            }

        n_results = min(n_results, count)

        return self.collection.query(
            query_texts=[query],
            n_results=n_results,
            where=where,
            include=["documents", "metadatas", "distances"]
    )
    
    def get_memory(self, memory_id):
        self._check_initialized()

        return self.collection.get(
            ids=[str(memory_id)],
            include=["documents", "metadatas"]
        )

    def get_session_memories(self, session_id):
        self._check_initialized()

        return self.collection.get(
            where={"session_id": session_id},
            include=["documents", "metadatas"]
        )

    def get_all_memories(self):
        self._check_initialized()

        return self.collection.get(
            include=["documents", "metadatas"]
        )

    def count_memories(self):
        self._check_initialized()

        return self.collection.count()

    def close(self):
        self.collection = None
        self.client = None
