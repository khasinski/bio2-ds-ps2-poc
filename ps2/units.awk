# Translate the game compile recipes in the upstream Makefile into EE build inputs.
# SDK library recipes use a different compiler invocation and are outside this list.
$1 == "set" && $3 == "$(CC)" && $4 == "$(CCOPT)" {
    source = $(NF - 1)
    object = $NF
    gsub(/\\/, "/", source)
    if (source !~ /^Bio2\/prog\/.*\.C$/ || !sub(/^-o\$\(OUT\)\\/, "", object) || !sub(/\.OBJ$/, "", object))
        error("invalid source or output")

    overlay = flags = ""
    for (i = 5; i < NF - 1; i++) {
        option = $i
        if (sub(/^\$\(OVLOPT\)/, "", option))
            overlay = option
        else if (option ~ /^-D/)
            flags = flags (flags ? " " : "") option
        else
            error("unknown option " option)
    }
    if (seen[object]++)
        error("duplicate object " object)
    print "UNITS += " object
    print "SRC_" object " := " source
    if (overlay) print "OVL_" object " := " overlay
    if (flags) print "DEFS_" object " := " flags
    count++
}
END { if (!count) error("no game compile recipes found") }
function error(message) {
    print FILENAME ":" FNR ": " message > "/dev/stderr"
    exit 1
}
