function r = intc(a, b, f)
  // integral of the complex function f along the segment a-b
  deff("r=u(t)", "r=real(f(a+(b-a)*t)*(b-a))"); deff("r=v(t)", "r=imag(f(a+(b-a)*t)*(b-a))");
  r = intg(0, 1, u) + %i * intg(0, 1, v);
endfunction
