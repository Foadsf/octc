function gainplot(sys, varargin)
  [f, r] = %sci_frange(sys, varargin);
  %sci_grp();
  %gui_semilogx(f, 20 * log10(abs(r)), "b"); xgrid(-1); xlabel("Hz"); ylabel("dB");
endfunction
