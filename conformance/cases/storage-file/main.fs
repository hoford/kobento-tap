\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: main
  s" hello" s" a.txt" file! .n   s"  world" s" a.txt" file+ .n   s" a.txt" file@ .n .s
  s" x" s" b.txt" file! .n   s" 0123456789" s" a.txt" file! .n
  file-count .n   0 file-name .n .s   s" zz" file@ .n .s   s" a.txt" file-del .n   file-count .n
  s" ../etc" file@ .n drop ;
