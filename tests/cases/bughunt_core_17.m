% C17 (guard): complex division by complex zero follows C99 (Inf/NaN).
z = complex(1, 0) / complex(0, 0);
assert(isinf(real(z)) && isnan(imag(z)))
z = complex(0, 1) / complex(0, 0);
assert(isnan(real(z)) && isinf(imag(z)))
z = complex(1, 1) / complex(0, 0);
assert(isinf(real(z)) && isinf(imag(z)))
z = complex(0, 0) / complex(0, 0);
assert(isnan(real(z)) && isnan(imag(z)))
disp('ok bughunt_core_17')
