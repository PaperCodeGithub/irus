from memory.utils.episodic_memory import EpisodicMemory
from memory.utils.semantic_memory import SemanticMemory


class ContextHandler:
    def __init__(self, hot_memory, database_path, semantic_memory, table_name, session_id):
        self.hot_memory = hot_memory
        self.database_path = database_path
        self.semantic_memory = semantic_memory
        self.table_name = table_name
        self.session_id = session_id

        self.semantic_memory = semantic_memory
        self.semantic_memory.initialize()

    def get_context(self, text):
        if self.hot_memory is None:
            raise RuntimeError("Hot memory is not initialized")

        episodic_memory = EpisodicMemory(self.database_path)
        episodic_memory.initialize()

        try:
            with self.hot_memory.condition:

                if episodic_memory.table_exists(self.table_name):
                    episodic_history = episodic_memory.get_history(
                        self.table_name,
                        self.session_id,
                        limit=10
                    )
                else:
                    episodic_history = []

                hot_history = [
                    {
                        "role": message["role"],
                        "content": message["content"]
                    }
                    for message in self.hot_memory.messages
                    if message["session_id"] == self.session_id
                ]

                #facts = self.semantic_memory.relevant_facts(text)

                semantic_memories = self.semantic_memory.get_all_memories()

                return {
                    "semantic_memory": semantic_memories,
                    "history": [
                        {
                            "role": message["role"],
                            "content": message["content"]
                        }
                        for message in episodic_history
                    ] + hot_history
                }

        finally:
            episodic_memory.close()


    def close(self):
        self.semantic_memory.close()
