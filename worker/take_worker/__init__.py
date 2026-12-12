"""TAKE's worker: runs AI music models in a separate process (spec section 10).

The app starts it hidden. It prints ``TAKE_WORKER_PORT n`` and then talks JSON lines over 127.0.0.1.
It exits by itself when the app goes away (its stdin closes). It never uses the network.
"""

PROTOCOL_VERSION = 1
