% C30: lb_cdiv complex division by zero (lib builtins: csc/cot use lb_cdiv)
w = [1+1i, 0+0i];
c = csc(w);
assert(isinf(real(c(2))) && isnan(imag(c(2))));
assert(abs(c(1) - (0.6215180172 - 0.3039310016i)) < 1e-9);
disp('ok bughunt_lib_30')
