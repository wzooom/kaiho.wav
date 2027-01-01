// Runs the jobs of renderings.js in the background, so that the page stays smooth.
import { runJob } from './render-jobs.js';

onmessage = async ({ data: job }) => {
  try {
    postMessage({ result: await runJob(job) });
  } catch (error) {
    postMessage({ error: String(error) });
  }
};
