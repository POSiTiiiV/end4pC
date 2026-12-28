#!/bin/sh
# The apps of the shell under plain names (Files, not Fil3s) wherever people read them. The programs, their commands and files keep their names
# (end4pC-fil3s, `end4pC fil3s`, docs/fil3s.md), so settings stay valid and the official version can still be merged. Run it again after a merge.
cd "$(dirname "$0")/.." || exit 1
git grep -lIE 'Play3r|Fil3s|T3xt|Imag3s|Calculat3|View3r|Disk ?Manag3r|Vid3os|Softwar3|T3rminal' -- . ':!tools/plain-app-names.sh' | tr '\n' '\0' | xargs -0r perl -0777 -CSD -i -pe '
    BEGIN { %n = (Play3r => "Player", Fil3s => "Files", T3xt => "Text", Imag3s => "Images", Calculat3 => "Calculator", View3r => "Viewer",
                  "Disk Manag3r" => "Disk Manager", DiskManag3r => "Disk Manager", Vid3os => "Videos", Softwar3 => "Software", T3rminal => "Terminal");
            $names = join "|", keys %n }
    if ($ARGV =~ /i18n/) { my $all = $_; s/^ *"($names)": "[^"\n]*",\n/index($all, qq("$n{$1}":)) >= 0 ? "" : $&/gme }  # (the plain word has its translation already)
    s/(?<![A-Za-z0-9_:])($names)(?![A-Za-z0-9_])(?!, KDialog)/$n{$1}/g'
