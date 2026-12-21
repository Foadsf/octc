function [hs, pols, zers, gain] = analpf(n, fdesign, rp, omega)
  zers = [];
  select fdesign
  case "butt" then [pols, gain] = zpbutt(n, omega);
  case "cheb1" then [pols, gain] = zpch1(n, sqrt(1 / (1 - rp(1)) ^ 2 - 1), omega);
  else error("analpf: octc supports the designs butt and cheb1");
  end
  hs = syslin("c", gain, real(poly(pols, "s")));
endfunction
