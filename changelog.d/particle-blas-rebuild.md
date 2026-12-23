### Fixed
- Path tracing: particles emitted after a particle system's ray-traced structure was built no longer go missing. Particle systems now rebuild that structure every frame, outside the dynamic budgets, unless their update mode is set to refit, and dead particles are left out of it, so it no longer stretches to an emitter that follows the camera (#642).
