class HistoryRetainer:
    def __init__(self, history):
        self.history = history

    def retain(self, last_text): 
        messages = []

        if self.history:
            for message in self.history:
                messages.append({
                    "role": message["role"],
                    "content": message["content"]
                })

        messages.append({
            "role": "user",
            "content": last_text
        })
    
        return messages