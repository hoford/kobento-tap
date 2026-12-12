\ benchmark prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: fib ( n -- f ) dup 2 < if exit then dup 1- recurse swap 2 - recurse + ;
: work ( -- ) 24 fib .n ;
: main ['] work act:go on-action ;
