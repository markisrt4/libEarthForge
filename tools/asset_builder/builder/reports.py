"""Text presentation of the same records returned to JSON clients."""


def human(action, result):
    if action == "cache":
        if "removed" in result:
            yield f"Removed {result['layer']} {result['removed']}"
            return
        for row in result["entries"]:
            yield f"{row['layer']}  {row['key']}  {row['bytes']} bytes  {row['files']} files"
        yield f"Total  {result['bytes']} logical bytes"
        if result["verified"]:
            yield "Integrity verified"
    elif action == "capabilities":
        for name, backend in result.items():
            yield f"{name} @ {backend['revision']}"
            for entry in backend["capabilities"]:
                yield (
                    f"  {entry['kind']} {entry['format']} {entry['operation']} "
                    f"[{entry['support'].value}] {entry['evidence']}"
                )
            if not backend["capabilities"]:
                yield "  No registered paths match"
    elif action == "identities":
        for key, value in result.items():
            yield f"{key}  {value}"
    elif action == "plan":
        yield f"Operation  {result['operation']}"
        for row in result["required"]:
            yield (f"{row['status']}  {row['kind']} {row['format']} ({', '.join(row['backends'])})")
            for key in ("source", "dataset", "derivative"):
                yield f"  {key}  {row[key]}"
            if row["pending_receipts"]:
                yield "  Provisional until acquisition receipts are available"
            if match := row["installed"]:
                yield f"  {match['root']} ({match['bytes']} bytes)"
        for row in result["unsupported"]:
            yield (
                f"{row['support']}  {row['backend']} {row['kind']} {row['format']}  {row['reason']}"
            )
