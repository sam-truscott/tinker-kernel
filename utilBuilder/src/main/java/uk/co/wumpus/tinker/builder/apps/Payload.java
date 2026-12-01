package uk.co.wumpus.tinker.builder.apps;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.util.ArrayList;
import java.util.List;

import javax.annotation.Nonnull;

import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

import uk.co.wumpus.tinker.builder.util.ByteToHex;
import uk.co.wumpus.tinker.builder.util.Endian;
import uk.co.wumpus.tinker.builder.util.IntToByte;

/**
 * Writes the kernel binary followed by the application table and the applications.
 * The table starts at the word aligned end of the kernel binary (__text_end):
 * <ul>
 * <li>word 0: bytes from the start of the table to the end of the last application (0 if none)</li>
 * <li>words 1..n: offset of each application from the start of the table</li>
 * <li>word n+1: 0</li>
 * </ul>
 * Applications are page aligned within the image. The kernel reads the table in
 * kernel_initialise.c and starts its memory pool after the last application.
 */
public class Payload implements AutoCloseable {

	private static final Logger LOG = LoggerFactory.getLogger(Payload.class);
	static final int WORD_SIZE = 4;
	static final int PAGE_SIZE = 4096;
	@Nonnull private final RandomAccessFile fileWriter;
	@Nonnull private final Application kernel;
	@Nonnull private final Endian endian;
	@Nonnull private final List<Application> apps = new ArrayList<>();

	public Payload(
			@Nonnull final Endian endian,
			@Nonnull final File payload,
			@Nonnull final Application kernel) throws ApplicationException {
		LOG.debug("Creating payload at {} with endianness {}", payload, endian);
		this.endian = endian;
		this.kernel = kernel;
		try {
			this.fileWriter = new RandomAccessFile(payload, "rw");
		} catch (Exception e) {
			throw new ApplicationException("Failed to open the payload file for writing", e);
		}
	}

	public void addApplication(@Nonnull final Application app) {
		this.apps.add(app);
	}

	void write(@Nonnull final byte[] b) throws IOException {
		LOG.debug("Writing {} bytes to buffer at {}", b.length, this.length());
		if (LOG.isTraceEnabled()) {
			LOG.trace("Writing {}", ByteToHex.bytesToHex(b));
		}
		this.fileWriter.write(b);
	}

	public void writeToDisk() throws IOException, ApplicationException {
		LOG.debug("Writing buffer to disk");
		this.kernel.validate();
		LOG.info("Writing kernel to 0x{}", Integer.toString(length(), 16));
		this.kernel.copyTo(this);
		padTo(align(length(), WORD_SIZE));

		final int tableStart = length();
		final int tableEnd = tableStart + (WORD_SIZE * (this.apps.size() + 2));
		LOG.info("Application table at 0x{} to 0x{}",
				Integer.toString(tableStart, 16),
				Integer.toString(tableEnd, 16));
		final List<Integer> appStarts = new ArrayList<>(this.apps.size());
		int next = tableEnd;
		for (final Application app : this.apps) {
			app.validate();
			final int appStart = align(next, PAGE_SIZE);
			LOG.info("Process {} starts at 0x{} (table offset 0x{})", app,
					Integer.toString(appStart, 16),
					Integer.toString(appStart - tableStart, 16));
			appStarts.add(Integer.valueOf(appStart));
			next = appStart + app.length();
		}
		final int payloadSize = this.apps.isEmpty() ? 0 : next - tableStart;
		LOG.info("Applications end at 0x{} (table offset 0x{})",
				Integer.toString(next, 16),
				Integer.toString(payloadSize, 16));

		write(IntToByte.intToByteArray(payloadSize, this.endian));
		for (final Integer appStart : appStarts) {
			write(IntToByte.intToByteArray(appStart.intValue() - tableStart, this.endian));
		}
		write(IntToByte.intToByteArray(0, this.endian));

		LOG.debug("Writing apps to payload");
		for (int i = 0; i < this.apps.size(); i++) {
			final Application app = this.apps.get(i);
			padTo(appStarts.get(i).intValue());
			LOG.info("Writing {} to 0x{}", app, Integer.toString(length(), 16));
			app.copyTo(this);
		}
	}

	private void padTo(final int offset) throws IOException {
		final int padding = offset - length();
		if (padding > 0) {
			write(new byte[padding]);
		}
	}

	static int align(final int value, final int alignment) {
		return ((value + alignment - 1) / alignment) * alignment;
	}

	@Override
	public void close() {
		try {
			this.fileWriter.close();
		} catch (Exception e) {
			LOG.error("Failed to close the file writing buffer", e);
		}
	}

	public int length() throws IOException {
		return (int)this.fileWriter.length();
	}
}
