\ benchmark prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
create re 1024 floats allot  create im 1024 floats allot  create sig 1024 floats allot
: fill ( -- ) 1024 0 do i s>f 0.05e f* fsin sig i floats + f! loop ;
: once ( -- ) sig re 1024 vcopy  im 1024 0e vfill  re im 1024 fft drop ;
: work ( -- ) fill 200 0 do once loop re 1024 vrms .f ;
: main ['] work act:go on-action ;
