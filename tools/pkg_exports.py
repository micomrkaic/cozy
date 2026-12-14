"""What a package file exports (design entry 40): the names in its top-level
export("a", "b", ...) calls, or None when it has none (a file of plain
definitions, every name of which is the workspace's). Shared by the tools
that must know a face from a helper."""
import re

def exports(text):
    calls = re.findall(r'^export\((.*?)\)', text, re.M | re.S)
    if not calls:
        return None
    names = []
    for c in calls:
        names += re.findall(r'"([^"]+)"', c)
    return names

def top_level_names(text):
    return [m.group(1) for m in re.finditer(r'^let\s+([^\s=]+)\s*=', text, re.M)]
