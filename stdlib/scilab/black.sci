function black(sys, varargin)
  [f, r] = %sci_frange(sys, varargin);
  %sci_grp(); %gui_plot(phasemag(r), 20 * log10(abs(r)), "b"); %gui_plot(-180, 0, "k+");
  xgrid(-1); xlabel("Phase (deg)"); ylabel("Magnitude (dB)");
endfunction
