% C36: gamma/lgamma/erf/erfc defined for complex arguments
assert(abs(gamma(1+1i) - (0.4980156681 - 0.1549498283i)) < 1e-9);
assert(abs(lgamma(1+1i) - (-0.6509231993 - 0.3016403205i)) < 1e-9);
assert(abs(erf(1+1i) - (1.3161512817 + 0.1904534692i)) < 1e-9);
assert(abs(erfc(1+1i) - (-0.3161512817 - 0.1904534692i)) < 1e-9);
assert(abs(erf(4+0.5i) - 1) < 1e-7);
assert(abs(gamma(-0.5+0.5i) - (-1.5814778283 - 0.0548501708i)) < 1e-9);
disp('ok bughunt_lib_36')
