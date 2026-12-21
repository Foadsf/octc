function phaseplot(sys, varargin)
  [f, r] = %sci_frange(sys, varargin);
  %sci_grp();
  %gui_semilogx(f, phasemag(r), "b"); xgrid(-1); xlabel("Hz"); ylabel("degree");
endfunction
