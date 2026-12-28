# Sourced, not run. Sets FTLC_MARCH to the CPU ftlc shall compile for, or leaves it empty for
# ftlc's own default.
#
# On x86-64 that default is Haswell, and an ftlc built for it, like any program it builds, refuses
# to start on an older CPU. So where this machine lacks one of the instructions, compile for this
# machine instead. Set FTLC_MARCH to choose: sandybridge to build for such a CPU on a newer one,
# x86-64 for any.

if [ -z "$FTLC_MARCH" ] && [ "`uname -m`" = "x86_64" ] && [ -r /proc/cpuinfo ] ; then
    ftlc_cpu_flags=" `grep -m1 '^flags' /proc/cpuinfo | cut -d: -f2` "
    for i in movbe f16c rdrand fma avx2 bmi1 bmi2 abm ; do
        case "$ftlc_cpu_flags" in
            *" $i "*) ;;
            *) FTLC_MARCH=native ;;
        esac
    done
fi
