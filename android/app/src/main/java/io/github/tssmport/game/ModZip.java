package io.github.tssmport.game;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

final class ModZip {
    private ModZip() {}

    static boolean isMod(File dir) {
        if (new File(dir, "mod.ini").isFile()) return true;
        for (String name : new String[]{"assets", "files", "textures", "sounds", "fmv", "ini"}) {
            if (new File(dir, name).isDirectory()) return true;
        }
        return false;
    }

    private static boolean containsLevel(File dir) {
        File[] children = dir.listFiles();
        if (children == null) return false;
        for (File child : children) {
            if (child.isFile() && child.getName().toLowerCase(Locale.ROOT).endsWith(".hip")) return true;
            if (child.isDirectory() && containsLevel(child)) return true;
        }
        return false;
    }

    private static void clean(File dir) {
        File[] children = dir.listFiles();
        if (children != null) for (File child : children) clean(child);
        dir.delete();
    }

    static String install(InputStream source, File mods, String filename) throws IOException {
        if (!mods.isDirectory() && !mods.mkdirs()) throw new IOException("Cannot open the mods folder.");
        File stage = new File(mods, ".import-" + java.util.UUID.randomUUID());
        if (!stage.mkdir()) throw new IOException("Cannot create the temporary import folder.");
        try {
            File payload = new File(stage, "contents");
            if (!payload.mkdir()) throw new IOException("Cannot create the temporary import folder.");
            String prefix = payload.getCanonicalPath() + File.separator;
            byte[] buffer = new byte[65536];
            try (ZipInputStream zip = new ZipInputStream(source)) {
                ZipEntry entry;
                while ((entry = zip.getNextEntry()) != null) {
                    String path = entry.getName().replace('\\', '/');
                    if (path.startsWith("/") || path.indexOf('\0') >= 0 || path.split("/").length > 64)
                        throw new IOException("Invalid path in mod ZIP.");
                    for (String part : path.split("/")) {
                        if (part.equals("..")) throw new IOException("Invalid path in mod ZIP.");
                    }
                    File target = new File(payload, path).getCanonicalFile();
                    if (entry.isDirectory() && target.equals(payload.getCanonicalFile())) continue;
                    if (!target.getPath().startsWith(prefix)) throw new IOException("Invalid path in mod ZIP.");
                    File parent = entry.isDirectory() ? target : target.getParentFile();
                    if (!parent.isDirectory() && !parent.mkdirs()) throw new IOException("Cannot create a mod folder.");
                    if (entry.isDirectory()) continue;
                    if (!target.createNewFile()) throw new IOException("Duplicate file in mod ZIP.");
                    try (FileOutputStream output = new FileOutputStream(target)) {
                        int n;
                        while ((n = zip.read(buffer)) != -1) output.write(buffer, 0, n);
                    }
                }
            }
            String name = new File(filename).getName().replaceFirst("(?i)\\.zip$", "").trim();
            File root = payload;
            File[] children = root.listFiles();
            if (!isMod(root) && children != null && children.length == 1 && children[0].isDirectory()
                    && (isMod(children[0]) || (!children[0].getName().matches("(?i)[a-z][a-z0-9]")
                    && containsLevel(children[0])))) {
                root = children[0];
                name = root.getName();
            }
            if (!isMod(root)) {
                if (!containsLevel(root)) throw new IOException("This ZIP has no mod folders or levels.");
                File wrapper = new File(stage, "mod");
                if (!wrapper.mkdir() || !root.renameTo(new File(wrapper, "files")))
                    throw new IOException("Cannot prepare the level files.");
                root = wrapper;
            }
            if (name.isEmpty() || name.startsWith(".") || name.contains("\\") || name.contains("/"))
                throw new IOException("Rename the ZIP and try again.");
            File destination = new File(mods, name);
            synchronized (ModZip.class) {
                if (destination.exists()) throw new IOException("A mod named " + name + " is already installed.");
                if (!root.renameTo(destination)) throw new IOException("Cannot finish installing the mod.");
            }
            return name;
        } finally {
            clean(stage);
        }
    }
}
