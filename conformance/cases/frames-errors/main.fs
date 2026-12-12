\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: over-cap ( -- ) 1e 8 #items.v f>item ;
: count-over ( -- ) 9 #items list-n! ;
: bad-fid ( -- ) 1e 77 0 + f>field ;
: item-as-field ( -- ) 1e #items.v 0 + f>field ;
: str-into-num ( -- ) s" x" #f 0 + s>field ;
: main ['] over-cap catch .n ['] count-over catch .n ['] bad-fid catch .n ['] item-as-field catch .n ['] str-into-num catch .n ;
