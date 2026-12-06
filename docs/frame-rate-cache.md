# VSync-off cache preset

[BUILD] The cache service applies one prebuilt Windows MSDelta preset. It contains no pkgconfig key, decryption, text editing, encryption or PSARC repacker. Source, delta and reconstructed output are SHA-256 checked. Full cache archives are not included.

| Artifact | Bytes | SHA-256 |
|---|---:|---|
| Supported stock cache | 16,228,326 | A8354D470228F9311A59CD2161B76ECA0423750F9BB13F11AD2C63A679E6BAE1 |
| VSync-off cache | 16,228,265 | AC4A3B643549A444883F7B2E6F50DFBE909ECF9E788EEAE6800C89C53EF09D1D |
| Embedded MSDelta | 8,388 | 4DC84C9090CF2F5BDD0D5A83639DC8A2EED8AAB5ED9CB48614B1D5F82C74CAFE |

[RUN, owner report] The source preset changes only VSync=false and its plaintext-length payment comment. It was observed at 110-140 fps with gameplay working on the owner's rig. This is not a universal frame-rate guarantee. MultiThread and DefaultMemSize are outside this feature.

[BUILD] Apply accepts only stock; restore accepts only this exact VSync-off preset plus a verified stock backup. Unknown or modified caches, other builds/regions, and conflicting backups are refused. The stock backup is cache.psarc.rsmods-stock and is never overwritten. The service checks that Rocksmith is closed before preparing and again before committing. A new file is flushed beside the current cache, whose hash is rechecked, then File.Replace swaps it atomically. There is no non-atomic overwrite fallback. A shared lock serializes existing in-app cache writers; an exclusive transient lock file serializes separate instances of this feature. Failure before replacement retains the current cache and its verified backup.

[BUILD] Sixteen focused tests exercise the actual Windows delta API with synthetic data, apply/restore, unknown hashes, missing and conflicting backups, a running or newly started game, failed atomic replacement, external replacement before commit, and competing service instances. A private isolated-file check using the actual stock cache also reconstructed the exact target hash, restored the exact stock hash, and applied the same target again. No active game archive was modified by those tests.

[RESEARCH, publication decision] The 8,388-byte patch is a delta of encrypted/compressed game archive bytes. Small size, encryption, and requiring the user's stock file do not establish that distributing it is permitted. The owner and upstream maintainers must decide whether this derivative binary delta is acceptable, obtaining any permissions/review they need, before publishing it. This local prototype is not an assertion of redistribution rights. The opaque delta should remain unpublished while that decision is open.
