#!/bin/bash
set -eu
cd "$(dirname "$0")"
g=/home/lobster/kambuzi/reports/listi-all-5218/preview-5269/ssh
observe(){ "$g" "cd /boot/home/keyboard-qualification && python3 observe.py $1"; }
palette(){ python3 keys.py alt+shift+k; sleep .5; python3 keys.py n e w spc f o l d e r; observe query; }
palette
python3 shot.py shot search.png
python3 keys.py esc; sleep .3; observe cancel
palette
python3 keys.py ret; sleep .4
python3 shot.py shot prompt.png
python3 keys.py a 1 7 m a d e ret
sleep .7; observe done
python3 shot.py shot result.png
