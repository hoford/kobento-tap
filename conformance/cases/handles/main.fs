\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
variable kept  variable loose  variable rel
: use ( -- ) kept @ .s  loose @ ['] .s catch .n drop  rel @ ['] .s catch .n drop ;
: main
  s" kept" keep kept !  s" loose" loose !  s" released" keep dup rel ! release
  ['] use act:go on-action
  s" now" .s ;
