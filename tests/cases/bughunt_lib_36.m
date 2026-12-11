% erf/erfc are defined for complex arguments in Octave;
% gamma/lgamma/gammaln are not (they error on complex input)
assert(abs(erf(1+1i) - (1.3161512817 + 0.1904534692i)) < 1e-9);
assert(abs(erfc(1+1i) - (-0.3161512817 - 0.1904534692i)) < 1e-9);
assert(abs(erf(4+0.5i) - 1) < 1e-7);
assert(real(erf(4i)) == 0);
ok = false; try; gamma(1+1i); catch; ok = true; end; assert(ok);
ok = false; try; lgamma(1+1i); catch; ok = true; end; assert(ok);
disp('ok bughunt_lib_36')
