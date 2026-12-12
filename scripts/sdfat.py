from pathlib import Path

Import("env")


def guard_stream(env, node):
    source = Path(node.srcnode().get_abspath())
    code = source.read_text(encoding="utf-8")
    read = "  while (1) {\n    n = dir->read(buf, FS_DIR_SIZE);\n"
    if code.count(read) != 1:
        raise RuntimeError("Check the SdFat ExFatFile::openPrivate stream guard")

    # SdFat 2.3.1 clears m_flags on a file record and sets it on the stream.
    # Without the stream, openNext can pass a null name to cmpName.
    guard = """    if (inSet && !m_flags && !validExFatStream(buf, n, m_setCount)) {
      dir->m_error |= READ_ERROR;
      goto fail;
    }
"""
    code = '#include "exfat_directory.hpp"\n' + code.replace(read, read + guard)
    target = Path(env.subst("$BUILD_DIR")) / "ExFatFileGuarded.cpp"
    target.parent.mkdir(parents=True, exist_ok=True)
    if not target.exists() or target.read_text(encoding="utf-8") != code:
        target.write_text(code, encoding="utf-8")
    includes = [str(source.parent), "$PROJECT_INCLUDE_DIR", *env["CPPPATH"]]
    return env.Object(str(target), CPPPATH=includes)[0]


env.AddBuildMiddleware(guard_stream, "*/ExFatLib/ExFatFile.cpp")
