"""Engines the worker can run. A request names one; there is no fallback."""

import os

from .fake import FakeEngine


class Engines:
    def __init__(self, model_dir="", fake=False):
        self.model_dir = model_dir
        self.fake = fake
        self._model = None
        self._model_error = None

    def names(self):
        names = ["fake"] if self.fake else []
        if self.model_ready():
            names.append("model")
        return names

    def model_ready(self):
        return bool(self.model_dir) and os.path.isfile(os.path.join(self.model_dir, "READY"))

    def why_not(self, name):
        if name == "model":
            if not self.model_ready():
                return "The music model is not set up on this PC (setup_model.ps1, about 0.75 GB)."
            return self._model_error or "The music model could not start."
        return f"This worker has no engine called \"{name[:20]}\"."

    def get(self, name):
        if name == "fake" and self.fake:
            return FakeEngine()
        if name == "model" and self.model_ready():
            if self._model is None:
                try:
                    from .amt import AmtEngine  # needs torch, transformers and anticipation

                    self._model = AmtEngine(self.model_dir)
                except Exception as e:
                    self._model_error = f"The music model could not start: {type(e).__name__}: {e}"[:300]
                    return None
            return self._model
        return None
