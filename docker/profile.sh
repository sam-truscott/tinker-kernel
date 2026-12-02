# Debian's /etc/profile resets PATH for login shells (used by VS Code and `bash -l`), so put the toolchain back
case ":$PATH:" in
    *:/opt/tinker/arm-eabi/bin:*) ;;
    *) PATH=/opt/tinker/arm-eabi/bin:$PATH ;;
esac
export PATH
