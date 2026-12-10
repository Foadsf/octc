% C16: (0+0i) raised to a negative / imaginary power is Inf/NaN, not 0.
z = complex(0, 0) ^ (-1);
assert(isinf(real(z)) && isnan(imag(z)))
z = complex(0, 0) ^ (-2);
assert(isinf(real(z)) && isnan(imag(z)))
z = complex(0, 0) ^ (0 + 1i);
assert(isnan(real(z)) && isnan(imag(z)))
z = complex(0, 0) ^ 2;
assert(z == 0)
disp('ok bughunt_core_16')
