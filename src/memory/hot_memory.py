from collections import deque
import threading


class HotMemory:

    def __init__(self, session_id):
        self.session_id = session_id
        self.messages = deque()
        self.condition = threading.Condition()

    def add_message(self, role, content):
        with self.condition:
            self.messages.append({
                "session_id": self.session_id,
                "role": role,
                "content": content
            })
            self.condition.notify()

    def get_history(self):
        with self.condition:
            return list(self.messages)

    def wait_for_oldest(self):
        with self.condition:
            while not self.messages:
                self.condition.wait()

            return self.messages[0]

    def remove_oldest(self, message):
        with self.condition:
            if not self.messages:
                return False

            if self.messages[0] is message:
                self.messages.popleft()
                return True

            return False