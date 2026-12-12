\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: main
  s" one" s" k1" kv! .n   s" two" s" k2" kv! .n   s" uno" s" k1" kv! .n
  s" k1" kv@ .n .s   s" nope" kv@ .n .s   s" bad key!" kv@ .n .s   s" .hidden" kv@ .n drop
  2.5e s" f" kvf! .n   s" f" kvf@ .n .f   s" k2" kvf@ .n .f
  kv-count .n   0 kv-key .n .s   2 kv-key .n .s   9 kv-key .n .s
  s" k2" kv-del .n   s" k2" kv-del .n   kv-count .n ;
