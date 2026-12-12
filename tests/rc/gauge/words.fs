\ The rc: words the document lowers (tests/rc/make_doc.py) and the Tap runs in the VM.
rc: sweep ( F: pct -- deg ) 0e 100e fclamp 2.7e f* ;
rc: shape ( F: a b -- c ) fover fover f* frot frot fswap f- fabs fsqrt fmax fnegate 0.25e f* ;
rc: trig ( F: x y -- z ) fatan2 fsin 3e f** ;
