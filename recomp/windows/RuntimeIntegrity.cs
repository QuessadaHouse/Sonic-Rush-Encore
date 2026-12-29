using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Security.Cryptography;

// Verify the private runtime cache before any child executable is started.
// No repair or replacement is attempted when verification fails.
internal static class RuntimeIntegrity {
    internal static string Digest(Stream input) {
        using (var sha = SHA256.Create())
            return BitConverter.ToString(sha.ComputeHash(input)).Replace("-", "").ToLowerInvariant();
    }

    internal static void CheckId(string id) {
        if (id == null || id.Length != 64) throw new IOException("Invalid runtime fingerprint.");
        foreach (char c in id)
            if (!(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'f'))
                throw new IOException("Invalid runtime fingerprint.");
    }

    internal static void CheckNotReparse(string path) {
        if ((File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0)
            throw new IOException("Runtime cache contains a redirected path: " + Path.GetFileName(path));
    }

    static string MemberPath(string fullName, string root) {
        string name = fullName.Replace('\\', '/').TrimEnd('/');
        if (name.Length == 0) throw new IOException("Invalid runtime archive member.");
        foreach (string part in name.Split('/')) {
            if (part.Length == 0 || part == "." || part == ".." || part.EndsWith(".") ||
                part.EndsWith(" ") || part.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0)
                throw new IOException("Invalid runtime archive member.");
        }
        string path = Path.GetFullPath(Path.Combine(root, name.Replace('/', Path.DirectorySeparatorChar)));
        if (!path.StartsWith(root + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase))
            throw new IOException("Runtime archive member leaves cache.");
        return path;
    }

    static void Walk(string directory, HashSet<string> files, HashSet<string> directories) {
        foreach (string path in Directory.EnumerateFileSystemEntries(directory)) {
            CheckNotReparse(path);
            if (Directory.Exists(path)) {
                if (!directories.Remove(path)) throw new IOException("Unexpected directory in runtime cache.");
                Walk(path, files, directories);
            } else if (!files.Remove(path)) {
                throw new IOException("Unexpected file in runtime cache.");
            }
        }
    }

    internal static void Verify(ZipArchive archive, string directory) {
        string root = Path.GetFullPath(directory).TrimEnd(Path.DirectorySeparatorChar);
        CheckNotReparse(root);
        var files = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var directories = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var entry in archive.Entries) {
            string path = MemberPath(entry.FullName, root);
            bool isDirectory = entry.FullName.EndsWith("/") || entry.FullName.EndsWith("\\");
            if (isDirectory) {
                if (files.Contains(path)) throw new IOException("Conflicting runtime archive members.");
                directories.Add(path);
            } else {
                if (directories.Contains(path) || !files.Add(path)) throw new IOException("Duplicate runtime archive member.");
                if (!File.Exists(path)) throw new IOException("Runtime cache file is missing: " + entry.Name);
                // Reject junctions or symbolic links in the entire member path before reading it.
                for (string parent = Path.GetDirectoryName(path); !String.Equals(parent, root, StringComparison.OrdinalIgnoreCase); parent = Path.GetDirectoryName(parent)) {
                    CheckNotReparse(parent);
                    if (files.Contains(parent)) throw new IOException("Conflicting runtime archive members.");
                    directories.Add(parent);
                }
                CheckNotReparse(path);
                using (var expected = entry.Open())
                using (var actual = File.OpenRead(path))
                    if (actual.Length != entry.Length || Digest(actual) != Digest(expected))
                        throw new IOException("Runtime cache integrity check failed: " + entry.Name);
            }
            for (string parent = Path.GetDirectoryName(path); !String.Equals(parent, root, StringComparison.OrdinalIgnoreCase); parent = Path.GetDirectoryName(parent)) {
                if (files.Contains(parent)) throw new IOException("Conflicting runtime archive members.");
                directories.Add(parent);
            }
        }
        Walk(root, files, directories);
        if (files.Count != 0 || directories.Count != 0) throw new IOException("Runtime cache is incomplete.");
    }
}
