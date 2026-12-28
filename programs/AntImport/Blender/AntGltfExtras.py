"""Blender glTF export hook carrying Ant's authored image identity and residency policy."""

import hashlib
import json


bl_info = {"name": "Ant image metadata", "blender": (4, 0, 0), "category": "Import-Export"}


class glTF2ExportUserExtension:
    def gather_image_hook(self, image, export_image, sockets, export_settings):
        # The official exporter knows the original datablocks even when it has renamed or
        # repacked their channels. Looking up an exported file name would be ambiguous.
        sources = []
        original = getattr(export_image, "original", None)
        if original is not None:
            sources.append(original)
        channels = []
        for channel, fill in sorted(getattr(export_image, "fills", {}).items()):
            source = getattr(fill, "image", None)
            if source is not None and source not in sources:
                sources.append(source)
            channels.append((int(channel), source.get("antId") if source is not None else None,
                             getattr(fill, "src_chan", None), getattr(fill, "value", None)))
        if not sources:
            return
        extras = dict(image.extras or {})
        if len(sources) == 1 and sources[0].get("antId"):
            extras["antId"] = sources[0]["antId"]
        elif all(source.get("antId") for source in sources):
            identity = json.dumps(channels, separators=(",", ":"), default=str).encode("utf-8")
            extras["antId"] = "composed-" + hashlib.sha256(identity).hexdigest()
        authored = [s["antVirtualTexture"] for s in sources if "antVirtualTexture" in s]
        if authored:
            extras["antVirtualTexture"] = any(authored)
        if extras:
            image.extras = extras


def register():
    pass


def unregister():
    pass
