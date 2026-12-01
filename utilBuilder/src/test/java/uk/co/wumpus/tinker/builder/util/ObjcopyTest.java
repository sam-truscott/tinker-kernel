package uk.co.wumpus.tinker.builder.util;

import java.io.ByteArrayInputStream;
import java.io.File;
import java.util.concurrent.atomic.AtomicInteger;

import org.junit.Assert;
import org.junit.Test;
import org.mockito.MockedConstruction;
import org.mockito.Mockito;

@SuppressWarnings("static-method")
public class ObjcopyTest {

	@Test
	public void test() throws Exception {
		final File in = File.createTempFile("in-test-", ".tmp");
		final File out = File.createTempFile("out-test-", ".tmp");
		in.deleteOnExit();
		out.deleteOnExit();
		final AtomicInteger returnCode = new AtomicInteger(0);
		try (MockedConstruction<ProcessBuilder> builders = Mockito.mockConstruction(ProcessBuilder.class,
				(builder, context) -> {
					Assert.assertEquals("test-objcopy", ((String[]) context.arguments().get(0))[0]);
					final Process proc = Mockito.mock(Process.class);
					Mockito.when(proc.waitFor()).thenAnswer(i -> Integer.valueOf(returnCode.get()));
					Mockito.when(proc.getInputStream()).thenReturn(new ByteArrayInputStream(new byte[0]));
					Mockito.when(proc.getErrorStream()).thenReturn(new ByteArrayInputStream(new byte[0]));
					Mockito.when(builder.start()).thenReturn(proc);
				})) {
			final Objcopy copy = new Objcopy("test", in, out);
			Assert.assertTrue(copy.execute());

			returnCode.set(1);
			Assert.assertFalse(copy.execute());
			Assert.assertEquals(2, builders.constructed().size());
		} finally {
			in.delete();
			out.delete();
		}
	}
}
