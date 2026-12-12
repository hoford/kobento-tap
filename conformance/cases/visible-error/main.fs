\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: vis ( flag -- ) s" visible" .s .n ;
: err ( ior -- ) s" on-error" .s .n ;
: bad ( -- ) 1 0 / ;
: main ['] vis on-visible ['] err on-error ['] bad act:go on-action ;
