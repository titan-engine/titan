"""Publish the exact set of linked libraries from one successful hot build."""

import os
import sys
from pathlib import Path


def publish(marker, libraries):
    temporary = marker.with_name(marker.name + ".tmp")
    with temporary.open("w") as output:
        for library in libraries:
            info = library.stat()
            print(library.name, info.st_dev, info.st_ino, info.st_mtime_ns, file=output)
    os.replace(temporary, marker)


if __name__ == "__main__":
    publish(Path(sys.argv[1]), map(Path, sys.argv[2:]))
