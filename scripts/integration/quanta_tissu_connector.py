# Connector for quanta_tissu tissdb


class QuantaTissuConnector:
    """TissDB has no client yet, so this fails rather than report data as stored when it isn't."""

    def __init__(self, db_host, db_port):
        self.db_host = db_host
        self.db_port = db_port
        self.connection = None

    def connect(self):
        """Connects to the tissdb."""
        raise NotImplementedError(
            f"Cannot connect to tissdb at {self.db_host}:{self.db_port}: the TissDB client is not implemented."
        )

    def store_knowledge(self, knowledge_data):
        """Stores knowledge data in the tissdb."""
        raise NotImplementedError("Cannot store knowledge: the TissDB client is not implemented.")

    def disconnect(self):
        """Disconnects from the tissdb."""
        self.connection = None
