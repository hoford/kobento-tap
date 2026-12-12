\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
variable n  variable tid
: fire ( -- ) ms .n  n @ 1+ dup n !  3 = if tid @ cancel s" cancelled" .s then ;
: once ( -- ) s" once" .s ms .n ;
: main ['] fire 100 every tid !  ['] once 250 after drop ;
