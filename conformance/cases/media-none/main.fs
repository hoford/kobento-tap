\ conformance prelude
: .n ( n -- ) log-n ;
: .f ( F: r -- ) log-f ;
: .s ( s -- ) 1 log ;
: main med-state .n med-title s-len .n med-pos .f med-dur .f s" play" med-cmd .n 5e med-seek .n ;
