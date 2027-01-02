#! /bin/bash
#
# benchmark-table.sh RESULTS.tsv: the results of benchmark.sh as a table in Markdown, ftlc beside gcc
#
awk -F'\t' '
{ if (!($4 in unit)) order[++n] = $4; unit[$4] = $7; v[$4, $5] = $6; rev = $1; frev = $2; date = $3 }
END {
    printf "### %s, ftlc %s, %s\n\n| | ftlc | gcc | ftlc / gcc |\n|---|---:|---:|---:|\n", rev, frev, date
    for (i = 1; i <= n; i++) { w = order[i]; a = v[w, "ftlc"]; b = v[w, "gcc"]
        printf "| %s (%s) | %s | %s | %s |\n", w, unit[w], a, b, a != "" && b + 0 ? sprintf("%.2f", a / b) : "" }
}' "$1"
