#!/bin/sh
# Stands in for a helper, in the folder of the test. See helper.hpp.
case "$1" in
watch)
  printf 'one\tcable\t320\t640\t2\tiOS 27\tA phone\n\n'
  while read -r line; do
    printf '%s\n' "$line" >>log
  done
  ;;
use)
  echo "use $2" >>log
  while read -r line; do
    printf '%s\n' "$line" >>log
    case "$line" in
    whole) cat picture ;;
    'write end') exit 1 ;;
    esac
  done
  echo left >>log
  ;;
esac
