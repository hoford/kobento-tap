\ benchmark prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
create flags 8000 allot
: clear ( -- ) 8000 0 do 1 flags i + c! loop ;
: strike ( p -- ) dup dup + begin dup 8000 < while 0 over flags + c! over + repeat 2drop ;
: sieve ( -- n ) clear 0 8000 2 do flags i + c@ if 1+ i strike then loop ;
: work ( -- ) 0 10 0 do drop sieve loop .n ;
: main ['] work act:go on-action ;
