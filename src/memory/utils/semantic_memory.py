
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

    def relevant_facts(self, text, n_results=5,
                   max_distance=0.5, max_chars=2000):
        result = self.search_memory(query=text, n_results=n_results)

        if not result["documents"]:
            return []

        facts, used = [], 0
        for doc, distance in zip(result["documents"][0], result["distances"][0]):
            keep = distance <= max_distance and used + len(doc) <= max_chars
            print(f"[memory] {distance:.3f} {'KEEP' if keep else 'DROP'} {doc}")

            if keep:
                facts.append(doc)
                used += len(doc)

        return facts

    def close(self):
        self.collection = None
        self.client = None
