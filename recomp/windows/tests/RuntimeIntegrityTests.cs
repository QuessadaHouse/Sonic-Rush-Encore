using System;
using System.IO;
using System.IO.Compression;

// Harmless text-only fixtures; never builds or launches the game or installer.
internal static class RuntimeIntegrityTests {
    static void Rejected(Action action, string name) {
        try { action(); } catch (IOException) { Console.WriteLine("PASS " + name); return; }
        throw new Exception("Integrity check accepted " + name);
    }
    static void WriteEntry(ZipArchive archive, string name, string content) {
        using (var writer = new StreamWriter(archive.CreateEntry(name).Open())) writer.Write(content);
    }
    static int Main(string[] args) {
        string root = Path.Combine(Path.GetFullPath(args[0]), Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(Path.Combine(root, "scripts"));
        string file = Path.Combine(root, "scripts", "fixture.txt");
        File.WriteAllText(file, "expected content");
        using (var bytes = new MemoryStream()) {
            using (var archive = new ZipArchive(bytes, ZipArchiveMode.Create, true)) WriteEntry(archive, "scripts/fixture.txt", "expected content");
            bytes.Position = 0;
            using (var archive = new ZipArchive(bytes, ZipArchiveMode.Read, true)) {
                RuntimeIntegrity.Verify(archive, root); Console.WriteLine("PASS verified cache");
                File.WriteAllText(file, "altered content!");
                Rejected(() => RuntimeIntegrity.Verify(archive, root), "modified file");
                File.WriteAllText(file, "expected content");
                string extra = Path.Combine(root, "extra.txt"); File.WriteAllText(extra, "unexpected");
                Rejected(() => RuntimeIntegrity.Verify(archive, root), "unexpected file");
                File.Delete(extra); File.Delete(file);
                Rejected(() => RuntimeIntegrity.Verify(archive, root), "missing file");
                File.WriteAllText(file, "expected content");
                RuntimeIntegrity.Verify(archive, root); Console.WriteLine("PASS restored fixture");
            }
        }
        using (var bytes = new MemoryStream()) {
            using (var archive = new ZipArchive(bytes, ZipArchiveMode.Create, true)) WriteEntry(archive, "../escape.txt", "invalid");
            bytes.Position = 0;
            using (var archive = new ZipArchive(bytes, ZipArchiveMode.Read))
                Rejected(() => RuntimeIntegrity.Verify(archive, root), "archive traversal");
        }
        RuntimeIntegrity.CheckId(new string('a', 64)); Console.WriteLine("PASS valid fingerprint");
        Rejected(() => RuntimeIntegrity.CheckId("../invalid"), "invalid fingerprint");
        Console.WriteLine("ALL 8 CHECKS PASSED");
        return 0;
    }
}
