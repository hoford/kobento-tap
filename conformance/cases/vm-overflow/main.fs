\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: deep ( n -- ) dup 0> if 1- recurse then ;
: push-many 0 begin 1+ dup again ;
: fpush-many begin 1e again ;
: main
  10 ['] deep catch .n drop
  500 ['] deep catch .n
  ['] push-many catch .n
  ['] fpush-many catch .n
  depth .n fdepth .n ;
