function r = intl(a, b, z0, rad, f)
  // integral of the complex function f along the arc z0 + rad*exp(i*t), a <= t <= b
  deff("r=u(t)", "r=real(f(z0+rad*exp(%i*t))*%i*rad*exp(%i*t))"); deff("r=v(t)", "r=imag(f(z0+rad*exp(%i*t))*%i*rad*exp(%i*t))");
  r = intg(a, b, u) + %i * intg(a, b, v);
endfunction
