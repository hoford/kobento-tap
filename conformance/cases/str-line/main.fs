\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: show ( s n -- ) s-line dup s-len .n .s ;
: main
  s" Title
second line

last" dup 0 show  dup 1 show  dup 2 show  dup 3 show  dup 4 show  -1 show
  s" one" dup 0 show 1 show  s" " 0 show  s" a
" 1 show ;
