\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: main
  s" 0123456789" s" a" kv! .n   s" 0123456789" s" b" kv! .n   s" x" s" c" kv! .n
  s" 01234567890123456789" s" a" kv! .n   s" short" s" a" kv! .n   kv-count .n
  s" a" kv-del .n   s" a" kv-del .n   s" z" s" b" kv! .n ;
