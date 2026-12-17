\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: show ( -- ) med-state .n med-title .s med-pos .f ;
: main
  med-state .n med-app .s med-title .s med-artist .s med-album .s med-art .s med-pos .f med-dur .f ;
: go ( -- )   s" toggle" med-cmd .n show  s" next" med-cmd .n show  42.25e med-seek .n show
  -3e med-seek .n show  s" seek" med-cmd .n  s" bogus" med-cmd .n ;
: main  main ['] go act:go on-action ;
