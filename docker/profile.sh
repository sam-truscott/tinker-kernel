# Debian's /etc/profile resets PATH for login shells (used by VS Code and `bash -l`), so put the toolchains back
for tool_dir in /opt/tinker/aarch64-elf/bin /opt/tinker/arm-eabi/bin; do
    case ":$PATH:" in
        *:"$tool_dir":*) ;;
        *) PATH=$tool_dir:$PATH ;;
    esac
done
export PATH
