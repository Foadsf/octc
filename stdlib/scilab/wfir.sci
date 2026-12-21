function [wft, wfm, fr] = wfir(ftype, forder, cfreq, wtype, fpar)
  // windowed-sinc FIR filter
  m = (forder - 1) / 2; t = (0:forder - 1) - m;
  function h = lowpass(fc)
    h = 2 * fc * ones(t); k = find(t <> 0); h(k) = sin(2 * %pi * fc * t(k)) ./ (%pi * t(k));
  endfunction
  d = bool2s(t == 0);
  select ftype
  case "lp" then h = lowpass(cfreq(1));
  case "hp" then h = d - lowpass(cfreq(1));
  case "bp" then h = lowpass(cfreq(2)) - lowpass(cfreq(1));
  case "sb" then h = d - lowpass(cfreq(2)) + lowpass(cfreq(1));
  end
  if wtype == "kr" then w = window(wtype, forder, fpar(1)); elseif wtype == "ch" then w = window(wtype, forder, fpar); else w = window(wtype, forder); end
  wft = h .* w;
  if argn(1) > 1 then [wfm, fr] = frmag(wft, 256); end
endfunction
