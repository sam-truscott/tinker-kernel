# Debian's /etc/profile resets PATH for login shells (used by VS Code and `bash -l`), so put the toolchain back
case ":$PATH:" in
    *:/opt/tinker/llvm/bin:*) ;;
    *) PATH=/opt/tinker/llvm/bin:$PATH ;;
esac
export PATH
